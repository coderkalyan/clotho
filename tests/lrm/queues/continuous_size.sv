// 6.21, 10.3.2: size() is not a reference to an element, so a continuous assignment
// may use it, and follows the size as it changes.
module top;
  int q[$];
  int n;

  assign n = q.size();

  initial begin
    q.push_back(5);
    #1 $display("one %0d", n);
    q.push_back(6);
    q.push_back(7);
    #1 $display("three %0d", n);
    q.delete();
    #1 $display("none %0d", n);
  end
endmodule
