// 7.12.2, 11.4.4: with x and z among the elements all are kept and the known ones are in
// order. Where the unknown ones land is open, so it is not printed.
module top;
  logic [7:0] kinds[7] = '{8'd77, 8'bxxxxxxxx, 8'd200, 8'bzzzzzzzz, 8'd3,
                           8'b1x0z0011, 8'b0000000x};
  logic [7:0] q[$];
  function automatic void check(string label, bit down);
    int n[7];
    logic [7:0] prev;
    bit seen;
    bit kept = 1;
    bit ordered = 1;
    foreach (q[i]) begin
      foreach (kinds[k]) if (q[i] === kinds[k]) n[k]++;
      if ((^q[i]) !== 1'bx) begin
        if (seen && (down ? q[i] > prev : q[i] < prev)) ordered = 0;
        prev = q[i];
        seen = 1;
      end
    end
    foreach (n[k]) if (n[k] != 40) kept = 0;
    $display("%s: size %0d kept %0d ordered %0d", label, q.size(), kept, ordered);
  endfunction
  initial begin
    for (int i = 0; i < 280; i++) q.push_back(kinds[i % 7]);
    q.sort();
    check("sort", 0);
    q.rsort();
    check("rsort", 1);
  end
endmodule
