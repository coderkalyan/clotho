// A nonblocking assignment can wait on an event of the represented instance
// before it updates that instance (9.4.5, 10.4.2).
interface bus;
  logic clk = 0;
  logic [7:0] d = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    #5 a.clk = 1;
    #5 a.clk = 0;
    #5 a.clk = 1;
  end

  initial begin
    #10 b.clk = 1;
    #10 b.clk = 0;
    #10 b.clk = 1;
  end

  initial begin
    v = b;
    v.d <= repeat (2) @(posedge v.clk) 8'h3c;
    #11 $display("at %0d: %h %h", $time, a.d, b.d);
    #5 $display("at %0d: %h %h", $time, a.d, b.d);
    #15 $display("at %0d: %h %h", $time, a.d, b.d);
  end
endmodule
