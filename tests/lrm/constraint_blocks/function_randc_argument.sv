// A randc variable that is an argument goes through its cycle, and x follows it (18.4.2,
// 18.5.11).
module t;
  class C;
    randc bit [1:0] y;
    rand bit [3:0] x;
    function bit [3:0] twice(bit [3:0] v);
      return 2 * v;
    endfunction
    constraint c { x == twice(y); }
  endclass

  C c;
  int failures;
  bit incomplete, wrong;
  bit [3:0] seen;

  initial begin
    c = new;
    repeat (50) begin
      seen = 0;
      repeat (4) begin
        if (c.randomize() != 1) failures++;
        if (c.x != 2 * c.y) wrong = 1;
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) incomplete = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("cycles: %s", incomplete ? "wrong" : "ok");
  end
endmodule
