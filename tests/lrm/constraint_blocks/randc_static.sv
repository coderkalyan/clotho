// A static randc variable has one cycle for all objects of the class (18.4.2).
module t;
  class C;
    static randc bit [1:0] x;
  endclass

  C a, b;
  int failures;
  bit incomplete;
  bit [3:0] seen;

  initial begin
    a = new;
    b = new;
    repeat (50) begin
      seen = 0;
      repeat (2) begin
        if (a.randomize() != 1) failures++;
        seen[C::x] = 1;
        if (b.randomize() != 1) failures++;
        seen[C::x] = 1;
      end
      if (seen != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
