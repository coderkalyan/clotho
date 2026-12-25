// Each call uses the current values of the state variables, also of one used as an array
// index (18.5.8, 18.4).
module t;
  class C;
    rand bit [7:0] a[3];
    int idx, value;
    constraint c { a[idx] == value; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.idx = 2;
    c.value = 100;
    ret = c.randomize();
    $display("returned %0d: a[2]=%0d", ret, c.a[2]);
    c.idx = 0;
    c.value = 200;
    ret = c.randomize();
    $display("returned %0d: a[0]=%0d", ret, c.a[0]);
  end
endmodule
