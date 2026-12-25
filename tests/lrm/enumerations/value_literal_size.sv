// 6.19: a literal value may be unsized, or sized exactly as the base type.
module top;
  enum bit [3:0] {bronze = 'h3, silver, gold = 'h5} unsized_values;
  enum bit [3:0] {copper = 4'h3, nickel, zinc = 4'h5} sized_values;
  enum {ten = 32'd10, eleven} default_base;
  initial begin
    $display("%0d %0d %0d", bronze, silver, gold);
    $display("%0d %0d %0d", copper, nickel, zinc);
    $display("%0d %0d", ten, eleven);
  end
endmodule
