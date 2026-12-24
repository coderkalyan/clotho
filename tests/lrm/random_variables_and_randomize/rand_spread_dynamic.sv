// 18.4, 18.4.1: the elements of a rand dynamic array take any value of their
// range and are drawn separately, so in 200 calls every bit of their exclusive
// or is seen as 1 and as 0. A correct simulator fails with probability below
// 1e-58.
class C;
  rand bit [7:0] d [];
endclass

module top;
  C p = new;
  bit [7:0] ones, zeros;
  int ok;

  initial begin
    p.d = new [2];
    repeat (200) begin
      ok += p.randomize();
      ones |= p.d[0] ^ p.d[1];
      zeros |= ~(p.d[0] ^ p.d[1]);
    end
    $display("ok=%0d ones=%b zeros=%b", ok, ones, zeros);
  end
endmodule
