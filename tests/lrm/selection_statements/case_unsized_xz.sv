// 12.5 with 5.7.1: an unsized 'bz or 'bx item is extended with z or x to the
// common length, here 64 bits.
module top;
  logic [63:0] all_x = {64{1'bx}};
  logic [63:0] all_z = {64{1'bz}};

  initial begin
    case (all_x)
      'bx:     $display("all_x: x");
      'bz:     $display("all_x: z");
      default: $display("all_x: default");
    endcase

    case (all_z)
      'bx:     $display("all_z: x");
      'bz:     $display("all_z: z");
      default: $display("all_z: default");
    endcase
  end
endmodule
