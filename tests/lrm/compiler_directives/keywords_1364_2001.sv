// "1364-2001" reserves the words of Table 22-2, such as localparam, signed,
// genvar and generate, but not uwire or logic (22.14.3).
`begin_keywords "1364-2001"
module t;
  localparam N = 2;
  reg signed [3:0] r;
  integer uwire, logic;
  genvar g;
  generate
    for (g = 0; g < N; g = g + 1) begin : row
      wire w;
      assign w = (g == 1);
    end
  endgenerate
  initial begin
    r = 4'b1111;
    uwire = 5;
    logic = 6;
    #1 $display("%0d %0d %0d %b%b", r, uwire, logic, row[1].w, row[0].w);
  end
endmodule
`end_keywords
