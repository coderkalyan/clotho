// The cycle of an enum variable has its named values only (18.3, 18.4.2).
module t;
  typedef enum bit [2:0] {RED = 1, GREEN = 4, BLUE = 6} color_t;

  class C;
    randc color_t color;
  endclass

  C c;
  int failures;
  bit incomplete;
  bit [7:0] seen;

  initial begin
    c = new;
    repeat (50) begin
      seen = 0;
      repeat (3) begin
        if (c.randomize() != 1) failures++;
        seen[c.color] = 1;
      end
      if (seen != 8'b0101_0010) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
