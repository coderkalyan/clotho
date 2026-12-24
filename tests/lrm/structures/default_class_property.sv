// 7.2.2, 8.7: default member values apply to class properties: a static one, one
// of each object, and the elements of an array.
module t;
  typedef struct {
    int a = 5;
    int b;
  } st;
  class holder;
    static st shared;
    st own;
    st arr[2];
  endclass
  holder o1, o2;

  initial begin
    $display("static %0d %0d", holder::shared.a, holder::shared.b);
    o1 = new;
    o1.own.a = 50;
    o2 = new;
    $display("first object %0d %0d", o1.own.a, o1.own.b);
    $display("second object %0d %0d", o2.own.a, o2.own.b);
    $display("array %0d %0d", o2.arr[1].a, o2.arr[1].b);
  end
endmodule
