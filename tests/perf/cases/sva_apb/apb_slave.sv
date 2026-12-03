// APB3 slave: a small register block. Register map (see ref.py for the full definition):
//   0x00 CTRL    RW  0 wait states      0x08 STATUS  RO  0 wait states (reads the successful-write count)
//   0x04 DATA    RW  1 wait state       0x0C SCRATCH RW  2 wait states
//   >= 0x10      unmapped: pslverr, reads 0
// pslverr is high only in the pready tick of an erroring transfer (a write to STATUS or any access
// to an unmapped address). A write takes effect in the pready tick.
module apb_slave (
    input  logic        pclk,
    input  logic        presetn,
    input  logic        psel,
    input  logic        penable,
    input  logic        pwrite,
    input  logic [7:0]  paddr,
    input  logic [31:0] pwdata,
    output logic        pready,
    output logic        pslverr,
    output logic [31:0] prdata
);
  logic [31:0] ctrl = 32'd0, data = 32'd0, scratch = 32'd0, nwr = 32'd0;
  logic [1:0] wcnt = 2'd0;

  wire [5:0] idx = paddr[7:2];
  wire access = psel && penable;
  wire mapped = idx <= 6'd3;
  wire ro_write = pwrite && idx == 6'd2;
  wire err = !mapped || ro_write;

  function automatic logic [1:0] waits(input logic [5:0] i);
    case (i)
      6'd1:    return 2'd1;
      6'd3:    return 2'd2;
      default: return 2'd0;
    endcase
  endfunction

  assign pready  = access && (wcnt == waits(idx));
  assign pslverr = pready && err;

  always_comb begin
    prdata = 32'd0;
    if (pready && !pwrite) begin
      case (idx)
        6'd0:    prdata = ctrl;
        6'd1:    prdata = data;
        6'd2:    prdata = nwr;
        6'd3:    prdata = scratch;
        default: prdata = 32'd0;
      endcase
    end
  end

  always @(posedge pclk or negedge presetn) begin
    if (!presetn) begin
      ctrl <= 32'd0;
      data <= 32'd0;
      scratch <= 32'd0;
      nwr <= 32'd0;
      wcnt <= 2'd0;
    end else if (access) begin
      if (pready) begin
        wcnt <= 2'd0;
        if (pwrite && !err) begin
          case (idx)
            6'd0: ctrl <= pwdata;
            6'd1: data <= pwdata;
            6'd3: scratch <= pwdata;
            default: ;
          endcase
          nwr <= nwr + 32'd1;
        end
      end else begin
        wcnt <= wcnt + 2'd1;
      end
    end else begin
      wcnt <= 2'd0;
    end
  end
endmodule
