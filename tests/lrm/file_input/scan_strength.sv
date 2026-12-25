// Table 21-7: %v matches exactly the three characters of 21.2.1.4, whose first
// two are a mnemonic or two digits. An integral variable receives the logic
// value, which for L and H is x.
module top;
  integer code;
  logic a, b, c, d, e, f;
  initial begin
    code = $sscanf("St0 Pu1 HiZ StX 520 65X", "%v %v %v %v %v %v",
                   a, b, c, d, e, f);
    $display("values %0d %b %b %b %b %b %b", code, a, b, c, d, e, f);
    code = $sscanf("PuH WeL", "%v %v", a, b);
    $display("H and L %0d %b %b", code, a, b);
    code = $sscanf("St0Pu1", "%v%v", a, b);
    $display("adjacent %0d %b %b", code, a, b);
  end
endmodule
