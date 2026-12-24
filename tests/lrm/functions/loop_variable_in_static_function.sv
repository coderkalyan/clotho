// 6.21: a variable declared in a for loop is automatic even in a static function,
// so the loop of the inner call does not disturb the outer one.
module top;
  int depth;
  int bodies;

  function void f();
    for (int i = 0; i < 2; i++) begin
      bodies++;
      if (depth == 0) begin
        depth = 1;
        f();
        depth = 0;
      end
    end
  endfunction

  initial begin
    f();
    $display("%0d", bodies);
  end
endmodule
