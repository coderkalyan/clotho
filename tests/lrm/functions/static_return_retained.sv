// 13.4.2: the implicit variable of a static function is static as well, so what a
// call reads from it, or leaves unassigned, is the value of the call before.
module top;
  function int by_if(bit set, int v);
    if (set) by_if = v;
  endfunction

  function int by_read(int x);
    by_read = by_read + x;
  endfunction

  function int by_case(int x);
    case (x)
      0: by_case = 5;
      1: by_case = 6;
    endcase
  endfunction

  function int by_loop(int x);
    for (int i = 0; i < x; i++) by_loop = i + 1;
  endfunction

  initial begin
    $display("if %0d", by_if(1'b1, 7));
    $display("if %0d", by_if(1'b0, 9));
    $display("read %0d", by_read(5));
    $display("read %0d", by_read(5));
    $display("case %0d", by_case(0));
    $display("case %0d", by_case(9));
    $display("case %0d", by_case(1));
    $display("case %0d", by_case(9));
    $display("loop %0d", by_loop(3));
    $display("loop %0d", by_loop(0));
    $display("loop %0d", by_loop(2));
    $display("loop %0d", by_loop(0));
  end
endmodule
