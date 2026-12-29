// A set whose element is x is an evaluation error, as the same set written out (LRM 11.4.13, 18.3,
// 18.5.12). The guard then fails the call, which changes nothing.
module t;
  class C;
    rand bit [3:0] x;
    logic [3:0] arr[2] = '{4'bxxxx, 4'd1};
    constraint c { (4'd5 inside {arr}) -> x == 3; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
