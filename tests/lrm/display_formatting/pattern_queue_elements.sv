// %p goes down into the elements of a queue: structures, queues of different sizes, and a
// vector of more than 64 bits, which holds 2 to the power 64. White space and index labels
// are removed before printing.
module top;
  typedef struct {
    int    a;
    string s;
  } rec_t;
  function automatic string plain(string s);
    string r = "";
    string num = "";
    string c;
    for (int i = 0; i < s.len(); i++) begin
      c = s.substr(i, i);
      if (c == " " || c == "\n" || c == "\t") continue;
      if (c >= "0" && c <= "9") num = {num, c};
      else begin
        if (c != ":" || num == "") r = {r, num, c};
        num = "";
      end
    end
    return {r, num};
  endfunction
  rec_t        r [$];
  int          n [$][$];
  logic [95:0] w [$];
  initial begin
    r = '{'{1, "hi"}, '{-3, "yo"}};
    n = '{'{5, 6}, '{7}};
    w = '{96'h1_0000_0000_0000_0000};
    $display("structures %s", plain($sformatf("%p", r)));
    $display("queues %s", plain($sformatf("%p", n)));
    $display("wide %s", plain($sformatf("%p", w)));
  end
endmodule
