// Elements of queues, dynamic arrays and associative arrays hold their own
// copy of a string.
module t;
  string s;
  string q[$];
  string d[];
  string m[int];
  initial begin
    s = "0123456789012345678901234567890123456789";
    q.push_back(s);
    d = new[1];
    d[0] = s;
    m[5] = s;
    s[0] = "X";
    $display("source [%s]", s);
    $display("queue [%s]", q[0]);
    $display("dynamic [%s]", d[0]);
    $display("associative [%s]", m[5]);
  end
endmodule
