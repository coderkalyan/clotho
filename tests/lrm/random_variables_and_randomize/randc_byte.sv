// A randc variable can have at least 8 bits. A signed one takes all 256 values of its range in
// each cycle (18.4.2).
module t;
  class C;
    randc byte x;
  endclass

  C c;
  int failures;
  bit incomplete;
  bit [255:0] seen;

  initial begin
    c = new;
    repeat (3) begin
      seen = 0;
      repeat (256) begin
        if (c.randomize() != 1) failures++;
        seen[c.x + 128] = 1;
      end
      if (seen != '1) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
