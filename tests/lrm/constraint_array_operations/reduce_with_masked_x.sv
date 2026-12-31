// A with expression that masks an x with 0 still reads it, which is an error although every term
// is 0 (18.3, 11.3.5, ruling). The call returns 0 and changes nothing (18.6.3).
module t;
  class C;
    rand bit [3:0] n;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    constraint c { n == s.sum() with (item & 4'd0); }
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
