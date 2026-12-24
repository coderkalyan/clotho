// 9.4.2: the size of each kind of variable-size array is an event when it
// changes, not when an element is written or the size stays the same.
module top;
  int a [];
  int q [$];
  byte stream [$];
  int aa [string];

  always @(a.size()) $display("dynamic array size at %0d", $time);
  always @(q.size()) $display("queue size at %0d", $time);
  always @($bits(stream)) $display("queue bits at %0d", $time);
  always @(aa.num()) $display("associative array num at %0d", $time);

  initial begin
    #1 a = new[3];              // t=1
    #1 a = new[3];
    #1 a[0] = 5;
    #1 a = new[5](a);           // t=4
    #1 a.delete();              // t=5
    #1 q.push_back(4);          // t=6
    #1 q[0] = 9;
    #1 void'(q.pop_front());    // t=8
    #1 stream.push_back(8'd1);  // t=9
    #1 stream[0] = 8'd2;
    #1 stream.push_back(8'd3);  // t=11
    #1 aa["x"] = 1;             // t=12, allocates
    #1 aa["x"] = 2;
    #1 aa["y"] = 1;             // t=14, allocates
    #1 aa.delete("x");          // t=15
  end
endmodule
