// 18.4.2: randc variables are solved first, without regard to the rand variables
// they are tied to, so the call fails when the next value of y leaves x no
// solution. That value counts as used: in each group of four calls y == 3 fails
// once and 0, 1 and 2 are each delivered once.
class C;
  randc bit [1:0] y;
  rand bit [1:0] x;
  constraint c { x > y; }
endclass

module top;
  C p = new;
  bit [3:0] seen;
  int solved;

  initial begin
    for (int group = 0; group < 4; group++) begin
      solved = 0;
      seen = 0;
      repeat (4)
        if (p.randomize() == 1) begin
          solved++;
          seen[p.y] = 1;
        end
      $display("group %0d: solved=%0d values=%b", group, solved, seen);
    end
  end
endmodule
