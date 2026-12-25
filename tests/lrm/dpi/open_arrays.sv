// 35.5.6.1: formals of an import with unsized packed and unpacked dimensions.
module t;
  import "DPI-C" function void imp_packed(input bit [] a);
  import "DPI-C" function void imp_packed_unnamed(logic []);
  import "DPI-C" function void imp_unpacked(input logic [31:0] a []);
  import "DPI-C" function void imp_packed_open(output logic [] a [3:1]);
  import "DPI-C" function void imp_both_open(inout bit [] a []);
  import "DPI-C" function void imp_two_dims(input int a [][]);
  import "DPI-C" function void imp_mixed(input int a [][1:4]);
  import "DPI-C" task imp_task(input bit [127:0] a []);
  initial $display("open arrays accepted");
endmodule
