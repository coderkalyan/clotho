module test;
  typedef struct packed { logic [3:0] code; int n; } item_t;
  item_t s;
  logic [3:0] r;

  initial begin
    s.code = 4'bxxxx;
    s.n = 1;
    r = s matches '{4'b0000, .*} ? 4'b1111 : 4'b0000;
    $display("r %b", r);
    if (s matches '{4'b0000, .*}) $display("match");
    else $display("no match");
  end
endmodule
