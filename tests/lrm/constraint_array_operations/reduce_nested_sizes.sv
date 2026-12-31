// A nested reduction covers rows whose different sizes are chosen in the same call
// (7.12.3, 18.5.7.2).
module t;
  class C;
    rand bit [3:0] m[2][];
    constraint sizes { foreach (m[i]) m[i].size() == i + 1; }
    constraint total { m.sum() with (item.sum() with (int'(item))) == 20; }
  endclass

  C c;
  bit failed, wrong_size, wrong_sum;
  int total;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      total = 0;
      for (int i = 0; i < 2; i++) begin
        if (c.m[i].size() != i + 1) wrong_size = 1;
        for (int j = 0; j < c.m[i].size(); j++) total += c.m[i][j];
      end
      if (total != 20) wrong_sum = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong size: %0d", wrong_size);
    $display("wrong sum: %0d", wrong_sum);
  end
endmodule
