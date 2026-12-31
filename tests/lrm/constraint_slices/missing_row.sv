// A slice of a row that does not exist is an evaluation error (18.5.12, ruling). The row is not
// read as an empty queue, which would give the sum 0. The call returns 0 and leaves n as it was
// (18.6.3).
module t;
  class C;
    rand int n;
    int rows[3][$];
    int r;
    constraint c { n == rows[r][0:1].sum(); }
  endclass

  C c;

  task automatic show(int r);
    int ret;
    c.r = r;
    c.n = 7;
    ret = c.randomize();
    $display("rows[%0d][0:1] returned %0d: %0d", r, ret, c.n);
  endtask

  initial begin
    c = new;
    c.rows[0] = {1, 2};
    c.rows[1] = {4, 8};
    c.rows[2] = {16, 32};
    show(5);
    show(2);
  end
endmodule
