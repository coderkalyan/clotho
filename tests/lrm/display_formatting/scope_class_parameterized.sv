// In a method of a parameterized class %m names the class and the method. How a
// specialization is written is left open, so only the parts are checked.
module top;
  class Box #(type T = int);
    T item;
    function string who();
      return $sformatf("%m");
    endfunction
  endclass
  function automatic bit has(string s, string part);
    for (int i = 0; i + part.len() <= s.len(); i++)
      if (s.substr(i, i + part.len() - 1) == part) return 1;
    return 0;
  endfunction
  initial begin : caller
    Box #(byte) b;
    string s;
    b = new;
    s = b.who();
    $display("class %0d", has(s, "top.Box"));
    $display("method last %0d", s.len() > 5 && s.substr(s.len() - 5, s.len() - 1) == "::who");
  end
endmodule
