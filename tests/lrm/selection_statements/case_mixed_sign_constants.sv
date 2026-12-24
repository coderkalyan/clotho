// 12.5 with 11.8.2: one unsigned expression makes both unsigned, so the shorter
// is zero-extended even if it is signed. In 6 both are signed.
module top;
  logic signed [2:0] n = 3'b111;
  logic signed [7:0] s = 8'hff;
  logic        [3:0] u = 4'hf;
  logic        [7:0] w = 8'h07;
  bit hit;

  task automatic show(string label, bit matched);
    if (matched) $display("%s: match", label);
    else         $display("%s: no match", label);
  endtask

  initial begin
    hit = 0; case (n) 4'b0111: hit = 1; endcase  show("1 signed 111, 4'b0111", hit);
    hit = 0; case (n) 4'b1111: hit = 1; endcase  show("2 signed 111, 4'b1111", hit);
    hit = 0; case (n) 3'b111:  hit = 1; endcase  show("3 signed 111, 3'b111", hit);
    hit = 0; case (u) -1:      hit = 1; endcase  show("4 unsigned f, -1", hit);
    hit = 0; case (w) 3'sb111: hit = 1; endcase  show("5 unsigned 07, 3'sb111", hit);
    hit = 0; case (s) n:       hit = 1; endcase  show("6 signed ff, signed 111", hit);
    hit = 0; case (s) 3'b111:  hit = 1; endcase  show("7 signed ff, 3'b111", hit);
  end
endmodule
