// Each row of a queue of queues has its own size: 2, 0 and 3.
module top;
  class C;
    rand bit [2:0] x;
    int qq[$][$];
    constraint c { foreach (qq[i, j]) x != qq[i][j]; }
  endclass

  C c;
  int row[$];
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    row = {1, 2};
    c.qq.push_back(row);
    row = {};
    c.qq.push_back(row);
    row = {4, 5, 7};
    c.qq.push_back(row);
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
