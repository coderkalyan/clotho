// 10.4.2: a property of an object whose handle is in a queue is not an element of
// the queue, so it is a legal target, and it outlives the element.
module top;
  class C;
    int x;
  endclass

  C q [$];
  C p;

  initial begin
    p = new;
    q.push_back(p);
    q[0].x <= 3;
    q.delete();
    $display("before x=%0d", p.x);
    #1 $display("after x=%0d", p.x);
  end
endmodule
