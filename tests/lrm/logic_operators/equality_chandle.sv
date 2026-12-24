// 11.4.5: the equality operators accept chandles and null.
module t;
  chandle c1, c2;
  initial begin
    $display("chandle and null: == %b != %b === %b !== %b", c1 == null, c1 != null, c1 === null, c1 !== null);
    $display("two null chandles: == %b != %b === %b !== %b", c1 == c2, c1 != c2, c1 === c2, c1 !== c2);
  end
endmodule
