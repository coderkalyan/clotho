// 13.4.1: built-in methods apply to the result of a user function, of another
// built-in method and of a system function.
module top;
  string s = "xyz";

  function string name();
    return "abcd";
  endfunction

  initial begin
    $display("function %0d", name().len());
    $display("method %c", s.toupper().getc(1));
    $display("system function %0d", $sformatf("%0d", 12345).len());
  end
endmodule
