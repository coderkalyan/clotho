// A string element of a queue, a dynamic array or an associative array is
// modified in place, and its neighbour is not.
module t;
  string q[$];
  string d[];
  string m[int];
  initial begin
    q.push_back("abc");
    q.push_back("def");
    q[1][0] = "X";
    $display("queue index [%s] [%s]", q[0], q[1]);
    q[1].putc(1, "Y");
    $display("queue putc [%s] [%s]", q[0], q[1]);
    q[1].itoa(77);
    $display("queue itoa [%s] [%s]", q[0], q[1]);
    d = new[2];
    d[0] = "abc";
    d[1] = "def";
    d[1][0] = "X";
    $display("dynamic index [%s] [%s]", d[0], d[1]);
    d[1].putc(1, "Y");
    $display("dynamic putc [%s] [%s]", d[0], d[1]);
    d[1].itoa(77);
    $display("dynamic itoa [%s] [%s]", d[0], d[1]);
    m[3] = "abc";
    m[8] = "def";
    m[8][0] = "X";
    $display("associative index [%s] [%s]", m[3], m[8]);
    m[8].putc(1, "Y");
    $display("associative putc [%s] [%s]", m[3], m[8]);
    m[8].itoa(77);
    $display("associative itoa [%s] [%s]", m[3], m[8]);
  end
endmodule
