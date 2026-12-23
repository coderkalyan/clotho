// 12.5.3: two matching expressions in one item are no violation of uniqueness,
// nor are two matching members of a case-inside item (12.5.4).
module top;
  int v = 5, p = 5, q = 5;

  initial begin
    unique case (v)
      p, q: $display("p or q");
      6:    $display("six");
    endcase
    unique case (v) inside
      [0:5], 5: $display("0 to 5 or 5");
      6:        $display("inside six");
    endcase
  end
endmodule
