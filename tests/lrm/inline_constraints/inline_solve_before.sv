// An inline block can order variables with solve before, as a class can: s is then 1 in
// about half the calls, and in 1 of 257 without it (18.5.9, 18.7).
module t;
  class C;
    rand bit s;
    rand bit [7:0] d;
  endclass
  C c = new;
  int ones, failed;
  initial begin
    repeat (1000) begin
      if (!c.randomize() with { s -> d == 0; solve s before d; }) failed++;
      ones += c.s;
    end
    $display("%0d %0d", failed, ones > 350 && ones < 650);
  end
endmodule
