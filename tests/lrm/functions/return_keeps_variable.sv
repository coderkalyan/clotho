// 13.4, 13.4.1: return supplies the result without writing the implicit variable,
// so a later call finds there what was last assigned to the name.
module top;
  function int unassigned(int mode);
    if (mode == 1) unassigned = 5;
    if (mode == 2) return 100;
  endfunction

  function int in_return(int x);
    return in_return + x;
  endfunction

  function int in_body(int x);
    if (x < 0) return 100;
    in_body = in_body + x;
  endfunction

  initial begin
    $display("unassigned %0d", unassigned(1));
    $display("unassigned %0d", unassigned(2));
    $display("unassigned %0d", unassigned(0));
    $display("read in return %0d", in_return(5));
    $display("read in return %0d", in_return(5));
    $display("read in body %0d", in_body(5));
    $display("read in body %0d", in_body(-1));
    $display("read in body %0d", in_body(5));
  end
endmodule
