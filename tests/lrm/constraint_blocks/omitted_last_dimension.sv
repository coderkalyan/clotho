// There is no iteration over an omitted dimension, so an empty row still
// gives one iteration. The row sizes are 0, 2 and 5.
module top;
  class C;
    rand bit [2:0] x;
    int qq[$][$];
    constraint c { foreach (qq[i]) x != qq[i].size(); }
  endclass

  C c;
  int row[$];
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.qq.push_back(row);
    row = {9, 9};
    c.qq.push_back(row);
    row = {9, 9, 9, 9, 9};
    c.qq.push_back(row);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
