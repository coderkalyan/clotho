// A slice that reaches outside a dynamic array is an evaluation error (18.5.12, ruling), and the
// size chosen by the call decides that. With size 2 the element d[2] does not exist, although it
// did before the call. The failed call leaves the array as it was (18.6.3).
module t;
  class C;
    rand bit [3:0] d[] = '{1, 2, 3, 4};
    int count;
    constraint size { d.size() == count; }
    constraint c { d[1:2].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int count);
    int ret;
    c.count = count;
    ret = c.randomize();
    $display("count %0d returned %0d: size %0d, d[1] %0d, d[2] %0d",
             count, ret, c.d.size(), c.d[1], c.d[2]);
  endtask

  initial begin
    c = new;
    show(2);
    show(3);
  end
endmodule
