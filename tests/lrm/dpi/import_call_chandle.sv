// 35.5.1.4, 35.5.6: a chandle carries a C pointer through SystemVerilog unchanged.
// size_t is taken as 64 bits wide.
module t;
  import "DPI-C" function chandle calloc(input longint unsigned n, input longint unsigned size);
  import "DPI-C" function chandle memset(input chandle p, input int c, input longint unsigned n);
  import "DPI-C" function longint unsigned strlen(input chandle p);
  import "DPI-C" function void free(input chandle p);
  chandle p, q;
  initial begin
    p = calloc(8, 1);
    $display("null %b", p == null);
    $display("cleared %0d", strlen(p));
    q = memset(p, 65, 3);
    $display("filled %0d", strlen(p));
    $display("same pointer %b", q == p);
    free(p);
  end
endmodule
