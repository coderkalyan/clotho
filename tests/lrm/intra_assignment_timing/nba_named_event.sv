// Nonblocking assignments of several kinds wait on a named event, then update as NBAs.
module t;
  event e;
  int x = 0;
  logic [3:0] a = 4'h0, b = 4'h0;
  logic [7:0] v = 8'h00, m [0:1] = '{8'h00, 8'h00};
  task show(string tag);
    $display("%s x=%0d", tag, x);
    $display("%s concat=%h %h", tag, a, b);
    $display("%s part=%h", tag, v);
    $display("%s element=%h", tag, m[1]);
  endtask
  initial begin
    x <= @e 1;
    {a, b} <= @e 8'hc5;
    v[5:2] <= @e 4'hf;
    m[1] <= repeat (2) @e 8'h77;
    #1 -> e;
    #0 show("inactive");
    #1 show("first");
    x <= @(e) 7;
    #2 $display("second x=%0d", x);
    $display("second element=%h", m[1]);
  end
  // The second trigger comes from a process other than the one that waits.
  initial begin
    #3;
    -> e;
  end
endmodule
