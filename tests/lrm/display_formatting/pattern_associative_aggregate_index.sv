// %p prints an entry whose index is an unpacked structure or an unpacked array with the
// whole index before the value. The form of such an index is left open, so only the
// numbers are compared, in order; the array index may have index labels of its own.
module top;
  typedef struct {
    byte b;
    int  i;
  } skey_t;
  typedef byte akey_t [2];
  function automatic string numbers(string s);
    string r = "";
    string num = "";
    string c;
    for (int i = 0; i < s.len(); i++) begin
      c = s.substr(i, i);
      if (c >= "0" && c <= "9") num = {num, c};
      else if (num != "") begin
        r = {r, " ", num};
        num = "";
      end
    end
    return r;
  endfunction
  int    a [skey_t];
  int    c [akey_t];
  skey_t k;
  akey_t j;
  string s;
  initial begin
    k = '{3, 30};
    a[k] = 7;
    $display("struct index%s", numbers($sformatf("%p", a)));
    j = '{4, 5};
    c[j] = 9;
    s = numbers($sformatf("%p", c));
    if (s == " 4 5 9" || s == " 0 4 1 5 9") $display("array index ok");
    else $display("array index%s", s);
  end
endmodule
