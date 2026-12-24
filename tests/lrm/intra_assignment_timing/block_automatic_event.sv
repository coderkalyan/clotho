// A blocking assignment may use an automatic variable in its event control.
module t;
  bit [1:0] clk = 2'b00;
  int a = 1;
  task automatic wait_bit(int i);
    a = @(posedge clk[i]) 2;
  endtask
  initial wait_bit(1);
  initial begin
    #2 clk[0] = 1;
    #1 $display("t=3 a=%0d", a);
    #2 clk[1] = 1;
    #1 $display("t=6 a=%0d", a);
  end
endmodule
