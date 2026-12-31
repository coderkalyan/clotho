// 11.4.14.1: an object reached through several handles is streamed for each; that is not a cycle.
module top;
  class C;
    byte a = 8'h5A;
  endclass
  C p;
  C list [$];
  byte q [$];
  initial begin
    p = new;
    list = '{p, p};
    q = {>>{list, p}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
endmodule
