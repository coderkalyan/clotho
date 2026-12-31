// An x element that the with expression does not read is no error: the expression uses only the
// index, or ?: selects the other arm for that element (18.5.7.2, 11.3.5, ruling).
module t;
  class C;
    rand int indexes, others;
    logic [3:0] s[3] = '{4'd4, 4'bxxxx, 4'd6};
    constraint c {
      indexes == s.sum() with (item.index);
      others == s.sum() with (item.index == 1 ? 0 : int'(item));
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("sum of indexes: %0d", c.indexes);
    $display("sum of other elements: %0d", c.others);
  end
endmodule
