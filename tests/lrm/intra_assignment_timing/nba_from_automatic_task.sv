// A pending assignment outlives the task whose automatic variables gave its value and index.
module t;
  bit clk = 0;
  int m [0:1] = '{0, 0}, n [0:1] = '{0, 0};
  task automatic put(int i, int v);
    m[i] <= #5 v;
    n[i] <= @(posedge clk) v;
  endtask
  initial begin
    put(0, 10);
    put(1, 20);
    #4 $display("t=4 delay %0d %0d", m[0], m[1]);
    $display("t=4 event %0d %0d", n[0], n[1]);
    #2 clk = 1;
    #1 $display("t=7 delay %0d %0d", m[0], m[1]);
    $display("t=7 event %0d %0d", n[0], n[1]);
  end
endmodule
