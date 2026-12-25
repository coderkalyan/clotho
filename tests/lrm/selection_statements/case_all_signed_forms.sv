// 12.5, 12.5.3, 12.5.4: a signed -1 matches the signed literal -1 when the case
// expression is narrower than the literal, as wide, or wider, in every form of
// the case statement. The instances run at different times.
module forms #(parameter int W = 4);
  logic signed [W-1:0] s;
  bit hit;

  task automatic show(string form, bit matched);
    if (matched) $display("W=%0d %s: match", W, form);
    else         $display("W=%0d %s: no match", W, form);
  endtask

  initial begin
    #(W);
    s = -1;
    hit = 0; case (s) -1: hit = 1; endcase                      show("case", hit);
    hit = 0; case (s) inside -1: hit = 1; endcase               show("inside", hit);
    hit = 0; unique case (s) 1, -1: hit = 1; 2: ; endcase       show("unique", hit);
    hit = 0; unique0 case (s) 1: ; -1: hit = 1; endcase         show("unique0", hit);
    hit = 0; priority case (s) -1: hit = 1; default: ; endcase  show("priority", hit);
    s = 1;
    hit = 0; case (s) -1: hit = 1; endcase                      show("1 against -1", hit);
  end
endmodule

module top;
  forms #(4)  narrower();
  forms #(32) equal();
  forms #(33) wider();
endmodule
