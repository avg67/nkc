--------------------------------------------------------------------------------
-- Project     : Single Chip NDR Computer
-- Module      : GDP 936X Display processor - Character rasterizer module
-- File        : gdp_character.vhd
-- Description :
--------------------------------------------------------------------------------
-- Author       : Andreas Voggeneder
-- Organisation : FH-Hagenberg
-- Department   : Hardware/Software Systems Engineering
-- Language     : VHDL'87
--------------------------------------------------------------------------------
-- Copyright (c) 2007 by Andreas Voggeneder
--------------------------------------------------------------------------------

library IEEE;
use IEEE.std_logic_1164.all;
use IEEE.numeric_std.all;
use work.DffGlobal.all;
use work.gdp_global.all;

entity gdp_character is
  generic(INT_CHR_ROM_g : boolean := true);
  port(clk_i        : in  std_ulogic;
       clk_en_i     : in  std_ulogic;
       reset_n_i    : in  std_ulogic;
       enable_i     : in  std_ulogic;
       ----------------------------------------------------------------------------------
       -- to command module (decoder)
       ----------------------------------------------------------------------------------
       -- start point
       x1_i          : in  coord_t;
       y1_i          : in  coord_t;
       
       --
       symbol_i      : in  symbol_t;
       color_i       : in  std_ulogic;
       cmd_stb_i     : in  std_ulogic;
       rom_page_i    : in  std_ulogic:='0';
       
       SymbolStyle_i : in  symbolStyle_t;
       scaleX_i      : in  scale_t;
       scaleY_i      : in  scale_t;
       raster_bg_i   : in  std_ulogic;
       -- 1: round the corners of scaled symbols (diagonal neighbours, like SAA5050)
       smooth_i      : in  std_ulogic := '0';
       
       -- busy strobe for decoder, indicates that module is working
       busy_o        : out std_ulogic;
       ------------------------------------------------------------------------
       -- interface to vram controller
       ------------------------------------------------------------------------
       -- coordinates of current pixel
       posx_o          : out coord_t;
       posy_o          : out coord_t;
       -- color write request
       wr_req_o        : out std_ulogic;
       -- data to write
       wr_pixel_o      : out std_ulogic;
       -- acknowledge that the data to write has been taken
       wr_ack_i        : in  std_ulogic;
       -- force write
--       last_wr_o       : out std_ulogic;
       -- indicates that last command hasn't been completed yet
--       busy_wr_i       : in  std_ulogic;
       ------------------------------------------------------------------------
       -- interface to char ROM (used only when INT_CHR_ROM_g = false)
       ------------------------------------------------------------------------
       rom_addr_o      : out std_ulogic_vector(8 downto 0);
       rom_data_i      : in  std_ulogic_vector(7 downto 0);
       rom_ena_o       : out std_ulogic;
       rom_busy_i      : in  std_ulogic;
       --
       char_rom_addr_i : in  std_ulogic_vector(8 downto 0):="000000000";
       char_rom_data_i : in  std_ulogic_vector(7 downto 0):="00000000";
       char_rom_we_i   : in  std_ulogic:='0';
       --------------------------
       -- Monitoring (Debug) signals
       --------------------------
       monitoring_o: out std_ulogic_vector(7 downto 0)
       );

end gdp_character;

architecture RTL of gdp_character is

  component gdp_font
  	port(
  		Clk	     : in  std_ulogic;
  		clk_en   : in  std_ulogic;
  		A	       : in  std_ulogic_vector(8 downto 0);
  		D	       : out std_ulogic_vector(7 downto 0)
  	);
  end component;
  
  component gdp_font_ram is
  	port (
  		Clk			: in  std_ulogic;
  		En			: in  std_ulogic;
  		Wr			: in  std_ulogic;
  		DIn			: in  std_ulogic_vector(7 downto 0);
  		Addr	  : in  std_ulogic_vector(9 downto 0);
  		Dout		: out std_ulogic_vector(7 downto 0)
  	);
  end component;
    
   -- state definition
  type char_state_t is (idle_e, wait_rom_e, draw_char_e, finish_e);

  -- state signals
  signal state, next_state           : char_state_t;

  -- current x and y position
  signal posx, next_posx : coord_t;
  signal set_posx        : std_ulogic;
  signal posy, next_posy : coord_t;
  signal set_posy        : std_ulogic;
  -- x,y pixel counters
  signal xpcnt, next_xpcnt : unsigned(2 downto 0); 
  signal set_xpcnt         : std_ulogic;
  signal ypcnt, next_ypcnt : unsigned(3 downto 0);
  signal set_ypcnt         : std_ulogic;
  --  x,y scale counters
  signal xscnt, next_xscnt : unsigned(3 downto 0);
  signal set_xscnt         : std_ulogic;
  signal yscnt, next_yscnt : unsigned(3 downto 0);
  signal set_yscnt         : std_ulogic;

  signal first, next_first : std_ulogic;  
  -- delta signals, one bit larger than coords
--  signal dx, next_dx : std_ulogic_vector(posWidth_c downto 0);
--  signal dy, next_dy : std_ulogic_vector(posWidth_c downto 0);

  -- write request
  signal next_wr_req : std_ulogic;
  signal wr_req      : std_ulogic;
  
  signal finished, next_finished : std_ulogic;

  -- command acknowledge expected signal
--  signal ack_expected, next_ack_expected : std_ulogic;
  signal wr_busy      : std_ulogic;
  -- force write
--  signal next_last_wr : std_ulogic;
  signal rom_addr     : std_ulogic_vector(9 downto 0);
  signal rom_data     : std_ulogic_vector(7 downto 0);
--  signal rom_data_tmp : std_logic_vector(7 downto 0);
  signal rom_ena      : std_ulogic;
  signal next_rom_ena : std_ulogic;
  signal wr_pixel     : std_ulogic;
  signal next_wr_pixel: std_ulogic;
  -- smoothing: neighbour columns of the current column and their read phase
  signal col_prev     : std_ulogic_vector(7 downto 0);
  signal col_next     : std_ulogic_vector(7 downto 0);
  signal rd_phase, next_rd_phase : unsigned(1 downto 0);
  signal rd_neighbours: std_ulogic;  -- read the neighbour columns (first sub-column)
  signal col_ofs      : unsigned(8 downto 0);
  signal char_pixel   : std_ulogic;  -- pixel of the (smoothed) scaled symbol
  signal smooth_en    : std_ulogic;  -- smoothing for this symbol (not for 0x7F, both scales >= 2)
  -- background mode: the whole advance width is written (gap column 5 / 4x4 block: 4 columns)
  signal last_col     : unsigned(2 downto 0);
  signal col_cur      : std_ulogic_vector(7 downto 0);  -- current column, empty behind the glyph
  -- smoothing: scale values (1..16), acc_a = (2*xscnt+1)*scaleY, acc_b = (2*yscnt+1)*scaleX,
  -- n_reg = 2*scaleX*scaleY (constant during a symbol)
  signal scale_x, scale_y : unsigned(4 downto 0);
  signal acc_a, acc_b     : unsigned(9 downto 0);
  signal n_reg            : unsigned(9 downto 0);
 
begin

    use_int_rom : if INT_CHR_ROM_g generate
--      char_rom: gdp_font
--        port map (
--          Clk    => clk_i,
--          clk_en => clk_en_i,
--          A	     => rom_addr,
--          D	     => rom_data
--      );
  char_rom: gdp_font_ram
    port map (
  		Clk	   => clk_i,
  		En	   => clk_en_i,
  		Wr	   => char_rom_we_i,
  		DIn	   => char_rom_data_i,
  		Addr   => rom_addr,
  		Dout   => rom_data
    );

    	
--      rom_data   <= std_ulogic_vector(rom_data_tmp);
      rom_addr_o <= (others => '0');
      rom_ena_o  <= '0';
    end generate;
    
    use_ext_rom : if not INT_CHR_ROM_g generate
      rom_addr_o <= rom_addr;
      rom_ena_o  <= rom_ena;
      rom_data   <= rom_data_i;
    end generate;

    -- latch rom_page_i to allow change during running char drawing
    -- smoothing: in wait_rom_e the columns x-1 (phase 0), x+1 (phase 1) and x (phase 2) are read
    -- Smoothing only if both scales are >= 2: at 1x1 nothing changes, and with one
    -- scale 1 (e.g. 2x1) the two half corners of a junction pixel (centre of M, W, X)
    -- would fill it completely. The raster symbol 0x7F is never smoothed.
    -- Without smoothing there are no extra read cycles.
    smooth_en     <= smooth_i when symbol_i /= X"7F" and scaleX_i /= "0001" and scaleY_i /= "0001" else
                     '0';
    rd_neighbours <= smooth_en when xscnt = 0 else '0';
    col_ofs <= (others => '1')                when state = wait_rom_e and rd_neighbours = '1' and rd_phase = 0 else
               to_unsigned(1, col_ofs'length) when state = wait_rom_e and rd_neighbours = '1' and rd_phase = 1 else
               (others => '0');

    process(symbol_i,xpcnt,rom_page_i,char_rom_addr_i,char_rom_we_i,col_ofs)
      variable tmp_v : unsigned(rom_addr'high-1 downto 0);
    begin
      tmp_v    := resize(unsigned(symbol_i)-32,tmp_v'length);
      tmp_v    := shift_left(tmp_v,2) + tmp_v; -- *5
      rom_addr <= rom_page_i & std_ulogic_vector(tmp_v+unsigned(xpcnt)+col_ofs);
      if char_rom_we_i='1' then
        rom_addr <= '1' & char_rom_addr_i;
      end if;
    end process;

    -----------------------------------------------------------------------------
    -- FSM registers
    -----------------------------------------------------------------------------
    fsm_regs: process (clk_i, reset_n_i)
    begin
      if reset_n_i = ResetActive_c then
        state            <= idle_e;
--        dx               <= (others => '0');
--        dy               <= (others => '0');
        posx             <= (others => '0');
        posy             <= (others => '0');
        first            <= '0';
        wr_req           <= inactivated_c;
--        ack_expected     <= inactivated_c;
--        last_wr_o        <= inactivated_c;
        xpcnt            <= (others => '0');
        ypcnt            <= (others => '0');
        xscnt            <= (others => '0');
        yscnt            <= (others => '0');
        wr_busy          <= inactivated_c;
if not INT_CHR_ROM_g then
        rom_ena          <= inactivated_c;
end if;
        wr_pixel         <= '0';
        col_prev         <= (others => '0');
        col_next         <= (others => '0');
        rd_phase         <= (others => '0');
        acc_a            <= (others => '0');
        acc_b            <= (others => '0');
        n_reg            <= (others => '0');
      elsif rising_edge(clk_i) then
        if clk_en_i = '1' then
          state            <= next_state;
          rd_phase         <= next_rd_phase;
          -- smoothing: no multiplier in the pixel path, the counters only restart or count up
          n_reg            <= resize(scale_x * scale_y, n_reg'length-1) & '0';
          if set_xscnt = activated_c then
            if next_xscnt = 0 then
              acc_a <= resize(scale_y, acc_a'length);
            else
              acc_a <= acc_a + resize(scale_y & '0', acc_a'length);
            end if;
          end if;
          if set_yscnt = activated_c then
            if next_yscnt = 0 then
              acc_b <= resize(scale_x, acc_b'length);
            else
              acc_b <= acc_b + resize(scale_x & '0', acc_b'length);
            end if;
          end if;
          -- neighbour columns, outside of the 5 columns empty
          if state = wait_rom_e and rd_neighbours = '1' then
            if rd_phase = 1 then
              col_prev <= rom_data;
              if xpcnt = 0 then
                col_prev <= (others => '0');
              end if;
            elsif rd_phase = 2 then
              col_next <= rom_data;
              if xpcnt >= 4 then
                col_next <= (others => '0');
              end if;
            end if;
          end if;
  --        dx               <= next_dx;
  --        dy               <= next_dy;
          wr_pixel   <= next_wr_pixel;
          if set_posx = activated_c then
            posx           <= next_posx;
          end if;
          if set_posy = activated_c then
            posy           <= next_posy;
          end if;
          first            <= next_first;
          if set_xpcnt = activated_c then
            xpcnt          <= next_xpcnt;
          end if;
          if set_ypcnt = activated_c then
            ypcnt          <= next_ypcnt;
          end if;
          if set_xscnt = activated_c then
            xscnt          <= next_xscnt;
          end if;
          if set_yscnt = activated_c then
            yscnt          <= next_yscnt;
          end if;
          if not INT_CHR_ROM_g then
            rom_ena        <= next_rom_ena;
          end if;
         
          wr_req           <= next_wr_req;
  --        ack_expected     <= next_ack_expected;
          finished         <= next_finished;
--          last_wr_o        <= next_last_wr;
          if next_wr_req = activated_c then
            wr_busy <= activated_c;
          
          elsif wr_ack_i = activated_c then
            wr_busy <= inactivated_c;
          end if;
        end if;
        
      end if;
    end process fsm_regs;
    
--    color_wr_req_o   <= wr_req;
    wr_req_o   <= wr_req;

    -----------------------------------------------------------------------------
    -- Pixel of the scaled symbol. With smooth_i an empty glyph pixel gets a
    -- rounded corner if the two neighbours at this corner are set and the
    -- diagonal neighbour is empty. Filled are the sub-pixels (xscnt,yscnt) with
    -- the centre in the triangle u + v < 1 (u,v: distance to the corner in pixels):
    --   A = (2*xscnt+1)*scaleY, B = (2*yscnt+1)*scaleX, N = 2*scaleX*scaleY
    --   (A, B: accumulators acc_a / acc_b, N: register n_reg)
    --   left/bottom: A+B<N, right/bottom: B<A, left/top: A<B, right/top: A+B>N
    -- Rows: ypcnt 0 = bit 7 (bottom), columns: xpcnt 0 = left.
    -----------------------------------------------------------------------------
    -- scale 0 = 16
    scale_x <= to_unsigned(16, scale_x'length) when scaleX_i = "0000" else
               resize(unsigned(scaleX_i), scale_x'length);
    scale_y <= to_unsigned(16, scale_y'length) when scaleY_i = "0000" else
               resize(unsigned(scaleY_i), scale_y'length);

    -- last column: with background (CTRL2 bit 5 and write pen) the advance width of the
    -- decoder (6 * scaleX, 4x4 block: 4 * scaleX), otherwise the 5 glyph columns
    last_col <= to_unsigned(5, last_col'length) when (raster_bg_i and color_i) = '1' and symbol_i /= X"81" else
                to_unsigned(3, last_col'length) when (raster_bg_i and color_i) = '1' else
                to_unsigned(4, last_col'length);
    col_cur  <= rom_data when xpcnt <= 4 else (others => '0');

    pixel_p: process (col_cur, col_prev, col_next, ypcnt, acc_a, acc_b, n_reg, smooth_en)
      variable r_v                            : integer range 0 to 7;
      variable p_v, l_v, rr_v, u_v, d_v       : std_ulogic;
      variable lu_v, ld_v, ru_v, rd_v         : std_ulogic;
      variable a_v, b_v, n_v, ab_v            : unsigned(10 downto 0);
      variable corner_v                       : std_ulogic;
    begin
      r_v  := to_integer(ypcnt(2 downto 0));
      p_v  := col_cur(7-r_v);
      l_v  := col_prev(7-r_v);
      rr_v := col_next(7-r_v);
      u_v  := '0'; lu_v := '0'; ru_v := '0';
      d_v  := '0'; ld_v := '0'; rd_v := '0';
      if r_v < 7 then
        u_v  := col_cur(6-r_v);
        lu_v := col_prev(6-r_v);
        ru_v := col_next(6-r_v);
      end if;
      if r_v > 0 then
        d_v  := col_cur(8-r_v);
        ld_v := col_prev(8-r_v);
        rd_v := col_next(8-r_v);
      end if;
      a_v  := resize(acc_a, a_v'length);
      b_v  := resize(acc_b, b_v'length);
      n_v  := resize(n_reg, n_v'length);
      ab_v := a_v + b_v;
      corner_v := '0';
      if (l_v and d_v and not ld_v) = '1' and ab_v < n_v then
        corner_v := '1';
      end if;
      if (rr_v and d_v and not rd_v) = '1' and b_v < a_v then
        corner_v := '1';
      end if;
      if (l_v and u_v and not lu_v) = '1' and a_v < b_v then
        corner_v := '1';
      end if;
      if (rr_v and u_v and not ru_v) = '1' and ab_v > n_v then
        corner_v := '1';
      end if;
      char_pixel <= p_v or (smooth_en and corner_v);
    end process pixel_p;
    
    
    -----------------------------------------------------------------------------
    -- Determine next state and output
    -----------------------------------------------------------------------------
    fsm_comb: process (wr_busy, first, SymbolStyle_i, raster_bg_i, color_i,
                       posx, posy, state, cmd_stb_i, scaleX_i, scaleY_i,
                       xpcnt, next_xpcnt, ypcnt, next_ypcnt,
                       xscnt, next_xscnt, yscnt, next_yscnt,
                       wr_ack_i, x1_i,y1_i, finished, wr_pixel,
                       enable_i,wr_req, rom_busy_i, rom_ena,
                       char_pixel, rd_phase, rd_neighbours, last_col)

      function calc_delta_f(size : in scale_t) return natural is
        variable size_v  : natural range 1 to 16;
        variable delta_v : std_ulogic_vector(7 downto 0);
      begin
        size_v := to_integer(unsigned(size)-1)+1;
--        delta_v := std_ulogic_vector(shift_left(to_unsigned(size_v,delta_v'length),2) +
--                                     shift_left(to_unsigned(size_v,delta_v'length),1));   -- *6
        delta_v := std_ulogic_vector(shift_left(to_unsigned(size_v,delta_v'length),3) - 2);
        return to_integer(unsigned(delta_v));
      end calc_delta_f;
    begin
    
      -- default assignments
      next_state           <= state;
      next_posx            <= (others => '-');
      set_posx             <= inactivated_c;
      next_posy            <= (others => '-');
      set_posy             <= inactivated_c;
--      next_dx              <= dx;
--      next_dy              <= dy;
      next_first           <= first;
      busy_o               <= activated_c;

      next_wr_req          <= inactivated_c;
--      next_ack_expected    <= ack_expected;
      next_finished        <= finished;
--      next_last_wr         <= inactivated_c;
      next_xpcnt           <= (others => '-');
      set_xpcnt            <= inactivated_c;
      next_ypcnt           <= (others => '-');
      set_ypcnt            <= inactivated_c;
      next_xscnt           <= (others => '-');
      set_xscnt            <= inactivated_c;
      next_yscnt           <= (others => '-');
      set_yscnt            <= inactivated_c;
      next_rom_ena         <= inactivated_c;
      next_wr_pixel        <= wr_pixel;
      next_rd_phase        <= (others => '0');
      
      case state is
        when idle_e =>
          busy_o            <= inactivated_c;
          next_finished     <= inactivated_c;
--          next_ack_expected <= inactivated_c;
    
          -- wait until inputs are flagged valid and
          -- last write access is completed
          if (enable_i and cmd_stb_i) = activated_c then 

            -- rasterizer line starting point is always (x1,y1)
            set_posx   <= activated_c;
            next_posx  <= x1_i;
            set_posy   <= activated_c;
            next_posy  <= y1_i;
            next_xpcnt <= (others => '0');
            set_xpcnt  <= activated_c;
            next_ypcnt <= (others => '0');
            set_ypcnt  <= activated_c;
            next_xscnt <= (others => '0');
            set_xscnt  <= activated_c;
            next_yscnt <= (others => '0');
            set_yscnt  <= activated_c;
--            next_first <= activated_c;
            -- proceed to setup state
            next_state <= wait_rom_e;
          end if;

        when wait_rom_e =>
--          if INT_CHR_ROM_g or 
--             (rom_ena or rom_busy_i)='0' then
            -- one idle cycle for Char-ROM
            -- (smoothing: 3 cycles to read the neighbour columns first)
            if rd_neighbours = '1' and rd_phase /= 2 then
              next_rd_phase <= rd_phase + 1;
            else
              next_state <= draw_char_e;
              next_first <= activated_c;
            end if;
--          end if;
        -----------------------------------------------------------------------
        -- draw symbols
        -----------------------------------------------------------------------
        when draw_char_e =>
          next_first <= inactivated_c;
          -- wait until acknowledge of last request occurs
          if wr_busy = inactivated_c or wr_ack_i = activated_c then
            if ((raster_bg_i and color_i) or char_pixel)='1' then
              next_wr_req   <= activated_c;
              next_wr_pixel <= color_i;
            end if;
            if (raster_bg_i and color_i)='1' then
              -- only activate bg-raster mode when active color is fg (Wr-Pen)
              next_wr_pixel <= char_pixel;
            end if;
            if first = inactivated_c then
              if SymbolStyle_i(1)='0' then
                -- normal draw
                set_posy   <= activated_c;
                next_posy  <= std_ulogic_vector(unsigned(posy) + 1);
                if SymbolStyle_i(0)='1' then
                  -- tilted draw. increment x-coordinate also
                  set_posx   <= activated_c;
                  next_posx  <= std_ulogic_vector(unsigned(posx) + 1);
                end if;
              else
                -- rotated draw
                set_posx   <= activated_c;
                next_posx  <= std_ulogic_vector(unsigned(posx) - 1);
                if SymbolStyle_i(0)='1' then
                  -- tilted draw. increment x-coordinate also
                  set_posy   <= activated_c;
                  next_posy  <= std_ulogic_vector(unsigned(posy) + 1);
                end if;
              end if;
            end if;
            if ypcnt /= 8 and yscnt < (to_integer(unsigned(scaleY_i)-1)) then
              set_yscnt  <= activated_c;
              next_yscnt <= yscnt + 1;
            else
              set_yscnt  <= activated_c;
              next_yscnt <= (others => '0');
              if ypcnt /= 8 then
                set_ypcnt  <= activated_c;
                next_ypcnt <= ypcnt + 1;
              else
                set_ypcnt  <= activated_c;
                next_ypcnt <= (others => '0');
                if SymbolStyle_i(1)='0' then
                  -- normal draw
                  set_posy   <= activated_c;
                  next_posy  <= y1_i;
                  if SymbolStyle_i(0)='1' then
                    -- tilted draw.
                    set_posx   <= activated_c;
                    next_posx  <= std_ulogic_vector(unsigned(posx) - calc_delta_f(scaleY_i));  -- 8*yscale - 2
                  else
                    set_posx   <= activated_c;
                    next_posx  <= std_ulogic_vector(unsigned(posx) + 1);
                  end if;
                  
                else
                  -- rotated draw
                  set_posx   <= activated_c;
                  next_posx  <= x1_i;
                  if SymbolStyle_i(0)='1' then
                    -- tilted draw.
                    set_posy   <= activated_c;
                    next_posy  <= std_ulogic_vector(unsigned(posy) - calc_delta_f(scaleY_i)); -- 8*yscale - 2
                  else
                    set_posy   <= activated_c;
                    next_posy  <= std_ulogic_vector(unsigned(posy) + 1);
                  end if;
                end if;
                next_state   <= wait_rom_e;
                next_rom_ena <= activated_c;
                next_wr_req <= inactivated_c;
                if xscnt < (to_integer(unsigned(scaleX_i)-1)) then
                  set_xscnt  <= activated_c;
                  next_xscnt <= xscnt + 1;
                else
                  set_xscnt  <= activated_c;
                  next_xscnt <= (others => '0');
                  set_xpcnt  <= activated_c;
                  next_xpcnt <= xpcnt + 1;
                  if xpcnt = last_col then
                    next_state   <= finish_e;
                  end if;
                end if;
              end if;
            end if;
          end if;
          

        when finish_e =>
          if wr_req='0' and
             (wr_busy = inactivated_c or wr_ack_i = activated_c) then
            next_state <= idle_e;
            busy_o     <= inactivated_c;
          end if; 
        when others =>
          next_state <= idle_e;
      end case;

      if enable_i = inactivated_c then
        next_state <= idle_e;
      end if;
    
    end process fsm_comb;
   
    -- build pixel
--    wr_data_o(rgb_color_t'range)                                         <= color_i;
--    wr_data_o(alpha_t'high+rgb_color_t'high+1 downto rgb_color_t'high+1) <= alpha_i;
--    wr_pixel_o <= color_i;
    wr_pixel_o <= wr_pixel;
    
    posx_o    <= posx;
    posy_o    <= posy;

--  with state select
--    monitoring_o(1 downto 0) <=  "00" when idle_e,
--                                 "01" when wait_rom_e,
--                                 "10" when draw_char_e,
--                                 "11" when finish_e;
--    monitoring_o(2) <= first;
--    monitoring_o(4) <= wr_busy;
--    monitoring_o(5) <= SymbolStyle_i(0);
--    monitoring_o(6) <= SymbolStyle_i(1);
--    monitoring_o(7) <= '0';
  monitoring_o <= symbol_i;
end rtl;
