// 35.5.6: packed arrays and packed structs as formal arguments.
module t;
  typedef struct packed {logic [3:0] hi; logic [3:0] lo;} pair_t;
  import "DPI-C" function void imp_packed(input bit [1:0][3:0] a, input pair_t p,
                                          output pair_t q, output logic [0:99] w);
  export "DPI-C" function exp_packed;
  function void exp_packed(input bit [1:0][3:0] a, input pair_t p,
                           output pair_t q, output logic [0:99] w);
    q.hi = a[0];
    q.lo = p.hi;
    w = '0;
    w[0] = 1'b1;
    w[1] = 1'bx;
    w[2] = 1'bz;
  endfunction
  pair_t q;
  logic [0:99] w;
  initial begin
    exp_packed(8'hA5, 8'hC3, q, w);
    $display("q=%h", q);
    $display("w=%b %b", w[0:3], w[96:99]);
  end
endmodule
