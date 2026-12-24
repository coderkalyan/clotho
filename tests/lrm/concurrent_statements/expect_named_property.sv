// 16.17: expect accepts an instance of a named property.
module top;
  bit clk, a, b;

  property next_is(x, y);
    @(posedge clk) x ##1 y;
  endproperty

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    expect (next_is(a, b))
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
  end

  initial begin
    tick(1, 0);
    tick(0, 1);
  end
endmodule
