// The result of $sformatf can be used where a string value can: in a concatenation, a
// comparison, a subroutine argument and another $sformatf.
module sformatf_string_value;
  string s;

  function string wrap(string t);
    return {"<", t, ">"};
  endfunction

  initial begin
    s = {"a", $sformatf("%0d", 5), "b"};
    $display("%s", s);
    $display("%b", $sformatf("%0d", 12) == "12");
    $display("%s", wrap($sformatf("%0h", 8'hab)));
    $display("%s", $sformatf("[%s]", $sformatf("%0d", 7)));
  end
endmodule
