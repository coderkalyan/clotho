// An empty result is assigned as the literal "" would be, which is equivalent to "\0": a
// queue or a dynamic array of byte gets one element, zero. A string becomes empty.
module output_empty_result;
  byte q [$];
  byte d [];
  string s;

  initial begin
    q = '{8'd1, 8'd2, 8'd3};
    d = new[4];
    s = "old";
    $swrite(q);
    $display("queue, size %0d: %h", q.size(), q[0]);
    $sformat(d, "");
    $display("dynamic array, size %0d: %h", d.size(), d[0]);
    $swrite(s);
    $display("string, length %0d", s.len());
  end
endmodule
