// $sformatf behaves like $sformat here too: too few arguments give a warning, and
// execution continues.
module sformatf_too_few;
  string fmt, s;
  int n;

  initial begin
    #1 n = int'($time) + 1;
    fmt = "v";
    repeat (n) fmt = {fmt, " %0d"};
    $display("before");
    s = $sformatf(fmt, 1);
    $display("after");
  end
endmodule
