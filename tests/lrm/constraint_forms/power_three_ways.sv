// Table 11-4: a constant expression, a statement and a constraint give one value, or x, for every
// pair of 3-bit operands, negative exponents included.
module t;
  logic signed [2:0] folded[8][8];
  for (genvar i = 0; i < 8; i++) begin : row
    for (genvar j = 0; j < 8; j++) begin : column
      localparam logic signed [2:0] B = i, E = j;
      localparam logic signed [2:0] P = B ** E;
      initial folded[i][j] = P;
    end
  end

  class C;
    rand bit signed [2:0] a, b, r;
    bit signed [2:0] x, y;
    constraint k { a == x; b == y; r == a ** b; }
  endclass

  C c;
  int statement_differs = 0, constraint_differs = 0, without_value = 0;

  initial begin
    c = new;
    #1;
    for (int i = 0; i < 8; i++) begin
      for (int j = 0; j < 8; j++) begin
        logic signed [2:0] p;
        c.x = i;
        c.y = j;
        p = c.x ** c.y;
        if (p !== folded[i][j]) statement_differs++;
        if ($isunknown(folded[i][j])) begin
          without_value++;
          if (c.randomize() != 0) constraint_differs++;
        end else if (c.randomize() != 1 || c.r !== folded[i][j]) constraint_differs++;
      end
    end
    $display("statement %0d, constraint %0d, x %0d", statement_differs, constraint_differs, without_value);
  end
endmodule
