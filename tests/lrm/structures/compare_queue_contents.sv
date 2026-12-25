// 11.2.2, 11.4.5: structures built separately are equal if their queue members hold the same
// elements. Queues of one size with another element differ, and so does a member beside
// equal queues.
module t;
  typedef struct {
    int x;
    int q[$];
  } st;
  st a, b;

  initial begin
    a.x = 1;
    a.q = {5, 6};
    b.x = 1;
    b.q = {5, 6};
    $display("same %b %b", a == b, a != b);
    b.q = {5, 7};
    $display("element %b %b", a == b, a != b);
    b.q = {5, 6};
    b.x = 2;
    $display("other member %b %b", a == b, a != b);
  end
endmodule
