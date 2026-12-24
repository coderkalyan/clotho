// 9.2.2.2.1: every variable read within the block is in the list, wherever in a
// statement the read is.
module top;
  int k, n, i, b, g, a;
  logic [7:0] v = 8'h00;
  int y_item, y_loop, y_arg, y_init, y_default;
  logic [3:0] y_index;

  function int pass(int x = g);
    return x;
  endfunction

  always_comb
    case (3)
      k:       y_item = 1;
      default: y_item = 0;
    endcase

  always_comb begin
    y_loop = 0;
    for (int j = 0; j < n; j++) y_loop = y_loop + 2;
  end

  always_comb begin
    y_index = 4'b0000;
    y_index[i] = 1'b1;
  end

  always_comb y_arg = $countones(v);

  always_comb begin
    automatic int t = b;
    y_init = t;
  end

  always_comb y_default = pass();

  always_comb if ($time > 0) $display("system task argument: %0d", a);

  initial begin
    #1;
    k = 3;
    n = 2;
    i = 1;
    v = 8'h07;
    b = 4;
    g = 6;
    #1;
    $display("case item: %0d", y_item);
    $display("loop condition: %0d", y_loop);
    $display("left-hand side index: %b", y_index);
    $display("system function argument: %0d", y_arg);
    $display("declaration initializer: %0d", y_init);
    $display("default argument: %0d", y_default);
    #1 a = 7;
  end
endmodule
