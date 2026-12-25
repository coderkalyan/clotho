// 7.10: a queue without an initial value is empty; an initial value may be an
// unpacked array concatenation or an assignment pattern, one element per item.
module top;
  byte none[$];
  string names[$] = {"Bob"};
  integer nums[$] = {3, 2, 7};
  int pat[$] = '{4, 5};
  int nothing[$] = {};

  initial begin
    $display("none %0d", none.size());
    $display("names %0d: %s", names.size(), names[0]);
    $display("nums %0d: %0d %0d %0d", nums.size(), nums[0], nums[1], nums[2]);
    $display("pat %0d: %0d %0d", pat.size(), pat[0], pat[1]);
    $display("nothing %0d", nothing.size());
  end
endmodule
