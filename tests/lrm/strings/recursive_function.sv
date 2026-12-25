// Each call of an automatic function has its own strings.
module t;
  string s;
  function automatic string flip(string a);
    string first;
    if (a.len() <= 1) return a;
    first = a.substr(0, 0);
    return {flip(a.substr(1, a.len() - 1)), first};
  endfunction
  initial begin
    s = flip("stressed");
    $display("[%s]", s);
  end
endmodule
