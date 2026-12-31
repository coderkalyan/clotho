// $ is the last index of the queue whose select it is in (7.10, A.8.4 footnote 47). In
// q[$][1:$] the first $ belongs to the queue of rows and the second to the selected row. In
// q[0][at[$]:$] the first belongs to the queue at.
module t;
  class C;
    rand int last_row, first_row, nested;
    int q[$][$] = '{'{1, 2, 4}, '{8, 16, 32, 64}};
    int at[$] = {5, 2};
    constraint c {
      last_row == q[$][1:$].sum();
      first_row == q[0][$-1:$].sum();
      nested == q[0][at[$]:$].sum();
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("last row from 1: %0d", c.last_row);
    $display("last two of first row: %0d", c.first_row);
    $display("first row from at[$]: %0d", c.nested);
  end
endmodule
