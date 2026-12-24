// 18.12.1: the arguments are solved together, so constraints that relate them
// hold after every call.
module top;
  int failed, broken;

  task stimulus(int length);
    int a, b, c, success;
    success = std::randomize(a, b, c) with { a < b; a + b < length; };
    if (success != 1) failed++;
    if (!(a < b && a + b < length)) broken++;
    success = std::randomize(a, b) with { b - a > length; };
    if (success != 1) failed++;
    if (!(b - a > length)) broken++;
  endtask

  initial begin
    repeat (50) stimulus(100);
    $display("failed=%0d broken=%0d", failed, broken);
  end
endmodule
