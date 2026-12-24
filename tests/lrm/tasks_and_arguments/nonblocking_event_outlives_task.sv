module top;
  logic go = 1'b0;
  int g;
  task automatic post(input int v);
    g <= @(go) v;
  endtask
  initial begin
    post(3);
    #1 $display("before g=%0d", g);
    go = 1'b1;
    #1 $display("after g=%0d", g);
  end
endmodule
