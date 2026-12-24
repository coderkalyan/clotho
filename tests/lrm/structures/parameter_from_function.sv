// 6.20.2, 13.4.3: a constant function can build the structure value of a
// parameter member by member.
module t;
  typedef struct {
    int w;
    int depth = 9;
  } cfg_t;

  function automatic cfg_t double_width(int w);
    cfg_t c;
    c.w = w * 2;
    return c;
  endfunction

  localparam cfg_t C = double_width(3);
  logic [C.w-1:0] v;

  initial begin
    v = '1;
    $display("%b %0d", v, C.depth);
  end
endmodule
