// 18.6.2: every class contains the two hooks, so they can be called on an object
// whose class does not define them. They change nothing.
class C;
  rand bit [7:0] x;
endclass

module top;
  C p = new;

  initial begin
    p.x = 4;
    p.pre_randomize();
    p.post_randomize();
    $display("x=%0d", p.x);
  end
endmodule
