// 18.4, 18.4.1: a rand member of a rand unpacked structure takes any value of
// its range, so in 200 calls every bit is seen as 1 and as 0. A correct
// simulator fails with probability below 1e-58.
typedef struct { rand bit [7:0] m; } us_t;

class C;
  rand us_t us;
endclass

module top;
  C p = new;
  bit [7:0] ones, zeros;
  int ok;

  initial begin
    repeat (200) begin
      ok += p.randomize();
      ones |= p.us.m;
      zeros |= ~p.us.m;
    end
    $display("ok=%0d ones=%b zeros=%b", ok, ones, zeros);
  end
endmodule
