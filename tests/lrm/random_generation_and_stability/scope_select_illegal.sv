// 18.12 (Syntax 18-11): an argument is the name of a variable, without a select.
module top;
  int a = 5;
  int arr [2];
  wire [31:0] w;
  int ok;
  initial begin
    ok = std::randomize(arr[0]) with { a < 6; };
    $display("ok=%0d", ok);
  end
endmodule
