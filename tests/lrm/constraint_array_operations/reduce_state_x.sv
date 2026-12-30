// An x bit in a state element of a reduction is an evaluation error (18.3, 18.5.7.2). The call
// returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] n;
    logic [3:0] s[2] = '{4'b00x0, 4'd1};
    constraint c { n == s.sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
