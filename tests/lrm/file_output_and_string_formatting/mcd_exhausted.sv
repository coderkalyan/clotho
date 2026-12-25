// Bit 0 is the standard output and bit 31 is reserved, so at most 30 files can be open
// through multichannel descriptors. Further opens return zero, not bit 31 or a bit in use.
module mcd_exhausted;
  logic [31:0] m, in_use;
  int refused, bad;
  string name;

  initial begin
    in_use = 0;
    refused = 0;
    bad = 0;
    for (int i = 0; i < 32; i++) begin
      name = $sformatf("file_output_and_string_formatting_mcd_exhausted_%0d.txt", i);
      m = $fopen(name);
      if (m === 0) refused++;
      else begin
        if (!$onehot(m) || m[31] || m[0] || (m & in_use) != 0) bad++;
        in_use = in_use | m;
      end
    end
    $display("bad descriptors: %0d", bad);
    $display("at least two refused: %b", refused >= 2);
    $fclose(in_use);
  end
endmodule
