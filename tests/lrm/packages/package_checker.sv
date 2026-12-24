// 26.2: a checker in a package may contain processes.
package p;
  checker edge_counter(event clock);
    int count = 0;
    always_ff @clock count <= count + 1;
    final $display("edges %0d", count);
  endchecker
endpackage

module top;
  logic clk = 0;
  p::edge_counter c(posedge clk);
  initial repeat (3) begin
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
