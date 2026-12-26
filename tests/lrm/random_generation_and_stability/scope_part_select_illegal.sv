// 18.12, 6.24.3: an argument is a variable of the scope, or a member of an unpacked
// structure or an element of an unpacked array, as 6.24.3 passes members. A
// part-select is neither.
module top;
  int a = 5;
  int ok;
  initial begin
    ok = std::randomize(a[7:4]);
    $display("ok=%0d", ok);
  end
endmodule
