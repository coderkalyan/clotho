module top;
  int q[$];
  int d[];
  int h[int];
  string s = "abc";
  task automatic read_queue(const ref int r[$]);
    $display("queue size %0d", r.size());
  endtask
  task automatic read_dynamic(const ref int r[]);
    $display("dynamic sum %0d", r.sum());
  endtask
  task automatic read_associative(const ref int r[int]);
    $display("associative exists %0d", r.exists(5));
  endtask
  task automatic read_string(const ref string r);
    $display("string length %0d", r.len());
  endtask
  initial begin
    q.push_back(1);
    q.push_back(2);
    d = new[2];
    d[0] = 3;
    d[1] = 4;
    h[5] = 6;
    read_queue(q);
    read_dynamic(d);
    read_associative(h);
    read_string(s);
  end
endmodule
