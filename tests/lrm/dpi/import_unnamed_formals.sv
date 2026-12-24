// 35.5.4: formal argument names are optional in an import declaration.
module t;
  typedef bit [7:0] octet_t;
  import "DPI-C" function real imp_real(real);
  import "DPI-C" function int imp_vector(bit [15:0]);
  import "DPI-C" function void imp_directions(input logic [127:0], output int, inout byte);
  import "DPI-C" function void imp_some(int, int named, string);
  import "DPI-C" function void imp_typedef(octet_t);
  import "DPI-C" task imp_task(int, output bit);
  initial $display("unnamed formals accepted");
endmodule
