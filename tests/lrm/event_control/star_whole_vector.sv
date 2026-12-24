// 9.4.2.2: @* adds the identifiers that appear, so a statement that reads one
// bit of a vector waits for the whole vector (example 6: state, not its bits).
module top;
  logic [3:0] a = 4'b0000;
  logic y = 0;

  always @* begin
    y = a[0];
    $display("ran at %0d", $time);
  end

  initial begin
    #1 a[3] = 1;
    #1 a[0] = 1;
  end
endmodule
